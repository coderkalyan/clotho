// 19.8.1: a sample() formal cannot be an inout, which has an output direction too.
module t;
  int w;
  covergroup cg with function sample (
      inout int v
    );
    cp: coverpoint w { bins b = {0}; }
  endgroup
  cg g = new;
endmodule
