// A with expression may not use a variable that is not an argument.
module test;
  bit [2:0] a;
  int lim;

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[0:7]} with (item < lim);
    }
  endgroup

  cg c;

  initial begin
    lim = 3;
    c = new;
    c.sample();
  end
endmodule
