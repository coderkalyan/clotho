// The data type of a coverpoint must be integral or real.
module test;
  covergroup cg;
    string cp: coverpoint "a";
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
