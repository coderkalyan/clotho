// Inside the covergroup, a coverpoint's name cannot be used to set its option.
module test;
  bit [3:0] a;

  covergroup cg;
    e: coverpoint a;
    e.option.weight = 2;
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
