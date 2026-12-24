// 19.8.1: a sample() formal cannot be used in a coverage option.
module t;
  covergroup cg with function sample (int v, int b);
    option.weight = b;
    cp: coverpoint v { bins x = {0}; }
  endgroup
  cg g = new;
  initial g.sample(0, 1);
endmodule
