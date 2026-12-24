// 19.8.1: a sample() formal cannot be an output.
module t;
  int w;
  covergroup cg with function sample (
      output int v
    );
    cp: coverpoint w { bins b = {0}; }
  endgroup
  cg g = new;
endmodule
