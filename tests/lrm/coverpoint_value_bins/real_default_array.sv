// The default bin of a real coverpoint may not be an array.
module test;
  real r;

  covergroup cg;
    cp: coverpoint r {
      bins b = {[0.0:1.0]};
      bins rest[] = default;
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
