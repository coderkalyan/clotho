// The result of a with expression must be assignment compatible with an integral
// type, which a string is not.
module test;
  localparam string S = "a";
  bit [2:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[0:7]} with (S);
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
