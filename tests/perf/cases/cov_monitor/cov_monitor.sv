// Covergroup-heavy monitor: one covergroup (value, range and array bins, transitions, ignore_bins,
// two crosses, one with an ignore_bins select) sampled once per transaction of an LCG stream, in
// five instances with option.at_least = 1, 100, 1000, 2000, 3000. ref.py defines the stream and
// the bins and predicts every number printed here.
//
// Two views of the same bins are printed. COV_BINS comes from shadow counters this testbench keeps
// with its own code (the LRM has no accessor for a bin's hit count); COV_CG is the covergroup's own
// answer, get_inst_coverage(covered, total) per instance: how many bins have at least `at_least`
// hits. Neither is a percentage.
module cov_top;
  localparam int unsigned N_TXNS = 30000;
  localparam int unsigned NTH = 5;

  logic tick = 1'b0;
`ifdef BENCH_MARKS
  bench_marker #(.ANY_CHANGE(1)) bench_marker_i (.clk(tick));  // unit: transactions
`endif

  logic [7:0] addr;
  logic [1:0] op;
  logic [3:0] len;
  logic [1:0] resp;

  covergroup cg;
    cp_addr: coverpoint addr {
      bins lo = {[0 : 63]};
      bins mid = {[64 : 191]};
      bins hi = {[192 : 255]};
      ignore_bins rsvd = {[250 : 255]};
    }
    cp_op: coverpoint op {
      bins rd = {0};
      bins wr = {1};
      bins rmw = {2};
      bins atomic = {3};
      bins rd_wr = (0 => 1);
      bins wr_rd = (1 => 0);
      bins seq123 = (1 => 2 => 3);
    }
    cp_opv: coverpoint op {
      bins rd = {0};
      bins wr = {1};
      bins rmw = {2};
      bins atomic = {3};
    }
    cp_len: coverpoint len {
      bins single = {1};
      bins few = {[2 : 4]};
      bins mlen[] = {[5 : 8]};
      bins many = {[9 : 15]};
      ignore_bins zero = {0};
    }
    cp_resp: coverpoint resp {
      bins okay = {0};
      bins err = {[1 : 3]};
    }
    x_op_resp: cross cp_opv, cp_resp;
    x_len_op: cross cp_len, cp_opv {
      ignore_bins single_atomic = binsof (cp_len.single) && binsof (cp_opv.atomic);
    }
  endgroup

  cg cgs[NTH];
  localparam int unsigned TH[NTH] = '{1, 100, 1000, 2000, 3000};

  // Shadow counters, one per bin, written from the bin definitions directly.
  int unsigned a_lo, a_mid, a_hi, a_ign;
  int unsigned o_cnt[4];
  int unsigned t_rd_wr, t_wr_rd, t_seq123;
  int unsigned l_cnt[7];  // single, few, mlen5, mlen6, mlen7, mlen8, many
  int unsigned l_ign;
  int unsigned r_ok, r_err;
  int unsigned xo[8];  // op * 2 + (resp != 0)
  int unsigned xl[7][4];  // len bin, op

  function automatic int lenbin(input logic [3:0] l);
    if (l == 0) return -1;
    if (l == 1) return 0;
    if (l <= 4) return 1;
    if (l <= 8) return 2 + (l - 5);
    return 6;
  endfunction

  logic [31:0] s;
  logic [3:0] r;
  logic [1:0] prev, prev2;
  int unsigned seen;
  int lb;
  int cov, tot;
  int unsigned xl_sum;

  initial begin
    for (int j = 0; j < NTH; j++) begin
      cgs[j] = new;
      cgs[j].option.at_least = TH[j];
    end
    s = 32'h5EED0001;
    seen = 0;
    for (int unsigned i = 0; i < N_TXNS; i++) begin
      s = s * 32'd1664525 + 32'd1013904223;
      addr = s[31:24];
      op = s[23:22];
      len = s[21:18];
      r = s[16:13];
      resp = (r == 0) ? 2'd1 : (r == 1) ? 2'd2 : (r == 2) ? 2'd3 : 2'd0;
      foreach (cgs[j]) cgs[j].sample();

      if (addr >= 250) a_ign++;
      else if (addr <= 63) a_lo++;
      else if (addr <= 191) a_mid++;
      else a_hi++;
      o_cnt[op]++;
      if (seen >= 1 && prev == 2'd0 && op == 2'd1) t_rd_wr++;
      if (seen >= 1 && prev == 2'd1 && op == 2'd0) t_wr_rd++;
      if (seen >= 2 && prev2 == 2'd1 && prev == 2'd2 && op == 2'd3) t_seq123++;
      lb = lenbin(len);
      if (lb < 0) l_ign++;
      else begin
        l_cnt[lb]++;
        if (!(lb == 0 && op == 2'd3)) xl[lb][op]++;
      end
      if (resp == 0) r_ok++;
      else r_err++;
      xo[op*2+(resp != 0)]++;
      prev2 = prev;
      prev = op;
      seen++;

      tick = ~tick;  // one flip per transaction, each in its own time step
      #1;
    end

    xl_sum = 0;
    for (int a = 0; a < 7; a++) for (int b = 0; b < 4; b++) xl_sum += xl[a][b];
    $display("COV_BINS n=%0d addr=%0d,%0d,%0d,%0d op=%0d,%0d,%0d,%0d trans=%0d,%0d,%0d len=%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d resp=%0d,%0d x_op_resp=%0d,%0d,%0d,%0d,%0d,%0d,%0d,%0d x_len_op=%0d,%0d,%0d,%0d,%0d",
             seen, a_lo, a_mid, a_hi, a_ign, o_cnt[0], o_cnt[1], o_cnt[2], o_cnt[3], t_rd_wr, t_wr_rd, t_seq123,
             l_cnt[0], l_cnt[1], l_cnt[2], l_cnt[3], l_cnt[4], l_cnt[5], l_cnt[6], l_ign, r_ok, r_err,
             xo[0], xo[1], xo[2], xo[3], xo[4], xo[5], xo[6], xo[7],
             xl[0][0], xl[1][1], xl[4][2], xl[6][3], xl_sum);
    $write("COV_CG");
    for (int j = 0; j < NTH; j++) begin
      void'(cgs[j].get_inst_coverage(cov, tot));
      $write(" %0d=%0d/%0d", TH[j], cov, tot);
    end
    $write("\n");
    $finish;
  end

  initial begin
    #1000000;
    $display("COV_TIMEOUT");
    $finish;
  end
endmodule
