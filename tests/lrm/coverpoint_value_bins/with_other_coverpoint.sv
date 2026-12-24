// Before with, only the name of the coverpoint being defined is allowed.
module test;
  bit [3:0] a, b;

  covergroup cg;
    pa: coverpoint a;
    pb: coverpoint b {
      bins mod4[] = pa with (item % 4 == 0);
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
