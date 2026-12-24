// Bins of a covergroup in a class may use global constants (lo) and instance
// constants (hi), which have the value of the covergroup's own object.
module test;
  int cov, tot;

  class holder;
    static const int lo = 2;
    const int hi;
    bit [3:0] v;

    covergroup cg;
      cp: coverpoint v {
        bins b[] = {[lo:hi]};
      }
    endgroup

    function new(int h);
      hi = h;
      cg = new;
    endfunction
  endclass

  holder h4, h9;

  initial begin
    h4 = new(4);
    h9 = new(9);
    h4.v = 7;
    h9.v = 7;
    h4.cg.sample();
    h9.cg.sample();
    void'(h4.cg.cp.get_inst_coverage(cov, tot));
    $display("2 to 4: %0d of %0d", cov, tot);
    void'(h9.cg.cp.get_inst_coverage(cov, tot));
    $display("2 to 9: %0d of %0d", cov, tot);
  end
endmodule
