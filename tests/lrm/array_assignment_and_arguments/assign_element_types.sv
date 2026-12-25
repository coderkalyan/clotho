module top;
  real rf [2];
  real rd [];
  real rq [$];
  string sf [2];
  string sd [];
  string sq [$];
  logic [99:0] wide;
  logic [99:0] lf [2];
  logic [99:0] ld [];
  logic [99:0] lq [$];
  initial begin
    rf = '{1.5, -2.25};
    rd = rf;
    rq = rd;
    $display("real: %0.2f %0.2f", rq[0], rq[1]);
    sf = '{"ab", "cde"};
    sd = sf;
    sq = sd;
    $display("string: %s %s", sq[0], sq[1]);
    wide = {4'h5, 88'h0, 4'bxxxx, 4'bzzzz};
    lf[0] = 100'd7;
    lf[1] = wide;
    ld = lf;
    lq = ld;
    $display("wide vector intact: %b %b", lq[0] === 100'd7, lq[1] === wide);
    $finish;
  end
endmodule
