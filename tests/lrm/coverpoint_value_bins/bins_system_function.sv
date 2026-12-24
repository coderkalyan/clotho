// Bins may only call constant system functions, which $urandom_range is not.
module test;
  bit [3:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins b = {[0:$urandom_range(7, 1)]};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
