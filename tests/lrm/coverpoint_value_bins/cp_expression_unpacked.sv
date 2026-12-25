// A coverpoint expression must be integral or real, not an unpacked array.
module test;
  bit [3:0] arr [2];

  covergroup cg;
    cp: coverpoint arr;
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
