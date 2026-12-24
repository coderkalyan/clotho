// The number of bins in the brackets must be an integral expression.
module test;
  bit [3:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins b[2.0] = {[0:3]};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
