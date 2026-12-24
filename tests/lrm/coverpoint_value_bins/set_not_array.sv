// Without braces, the values of a bin must be an array, not one number.
module test;
  localparam int V = 5;
  bit [3:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins b = V;
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
