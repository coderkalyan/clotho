// The unlabeled coverpoint is already called x, so x cannot be a label.
module test;
  bit [3:0] x, y;

  covergroup cg;
    coverpoint x;
    x: coverpoint y;
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
