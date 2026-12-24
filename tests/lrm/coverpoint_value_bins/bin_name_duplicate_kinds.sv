// Ignored bins share the names of the coverpoint with the other bins.
module test;
  bit [3:0] a;

  covergroup cg;
    cp: coverpoint a {
      bins twin = {1};
      ignore_bins twin = {2};
    }
  endgroup

  cg c;

  initial begin
    c = new;
    c.sample();
  end
endmodule
