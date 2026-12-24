// In a with expression, item has the type of the coverpoint: signed and 8 bits
// wide here, unlike the covered variable and unlike an int.
module test;
  bit [3:0] u;
  int cov, tot;

  covergroup cg;
    bit signed [7:0] cp: coverpoint u {
      bins width[] = {[1:3]} with ($bits(item) == 8);
      bins neg[] = {[-2:2]} with (item < 0);
    }
  endgroup

  cg c;

  initial begin
    c = new;
    u = 3;
    c.sample();
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%0d of %0d", cov, tot);
  end
endmodule
