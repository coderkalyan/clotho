// 19.8.1: a sample() formal cannot be used as the value of a bin.
module t;
  covergroup cg with function sample (int v, int b);
    cp: coverpoint v {
      bins x = {0};
      bins y = {b};
    }
  endgroup
  cg g = new;
  initial g.sample(0, 1);
endmodule
