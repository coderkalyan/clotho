// A coverpoint with a data type must also have a label.
module test;
  bit [3:0] a;

  covergroup cg;
    bit [1:0] coverpoint a;
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
