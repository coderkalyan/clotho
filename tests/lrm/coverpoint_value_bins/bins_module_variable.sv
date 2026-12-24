// Bins may not use a variable that is not an argument of the covergroup.
module test;
  bit [3:0] a;
  int lim;

  covergroup cg;
    cp: coverpoint a {
      bins b = {[0:lim]};
    }
  endgroup

  cg c;

  initial begin
    lim = 3;
    c = new;
    c.sample();
  end
endmodule
