#pragma once
/*
Copyright (c) 2026 Jonathan Borden <jonathan@loxation.com>
GPLv3.0 License (https://www.gnu.org/licenses/gpl-3.0.html)
*/
/* The convolution: uniformly partitioned overlap-save, in double precision.
 *
 * It works on blocks and adds no delay of its own: the output of a block is
 * complete when the block has been processed. What delay there is comes from
 * the filters, and from collecting a block of input. Large blocks cost the
 * least and suit files; small ones are for live sound. */

#include "filters.hpp"

#include <complex>
#include <cstddef>
#include <vector>

class convolver {
public:
    /* `block` is a power of two; 0 chooses the cheapest for the filters, up
     * to 65536. */
    explicit convolver(const filter_matrix &m, size_t block = 0);

    size_t block() const { return block_; }

    /* in[i] and out[o] point to block() samples for each channel. */
    void process(const double *const *in, double *const *out);

    /* Forget the past, as after a jump to another place. */
    void reset();

private:
    using cplx = std::complex<double>;
    struct part {
        int in;
        size_t index;             /* how many blocks back */
        std::vector<cplx> h;
    };

    int inputs_, outputs_;
    size_t block_, bins_, depth_ = 1, head_ = 0;
    std::vector<std::vector<part>> parts_;     /* for each output */
    std::vector<double> past_, time_;
    std::vector<cplx> spectra_;                /* [depth][input][bin] */
    std::vector<cplx> sum_;                    /* [output][bin] */
};
