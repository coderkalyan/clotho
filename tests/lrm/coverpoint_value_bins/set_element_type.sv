// The elements of a set expression must be assignment compatible with the
// coverpoint's type, which strings are not.
module test;
  localparam string V[2] = '{"a", "b"};
  bit [7:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = V;
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
