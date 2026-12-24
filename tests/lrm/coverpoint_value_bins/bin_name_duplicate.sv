// Two bins of a coverpoint may not have one name, even if one is an array.
module test;
  bit [3:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins twin = {1};
      bins twin[] = {2};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
