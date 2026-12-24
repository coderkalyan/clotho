// In a range, $ is the lowest or the highest value of the coverpoint's type.
module test;
  bit [3:0] a;
  int cov, tot;

  covergroup cg;
    cp: coverpoint a {
      bins lower[] = {[$:1]};
      bins upper[] = {[13:$]};
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 0; c.sample(); show("0");
    a = 15; c.sample(); show("15");
  end
endmodule
