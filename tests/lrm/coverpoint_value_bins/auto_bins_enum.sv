// An enum coverpoint has one automatic bin for each named constant, and none for
// a value without a name. auto_bin_max does not limit them.
module test;
  typedef enum {IDLE = 1, BUSY = 5, DONE = 9} state_t;
  state_t s;
  int cov, tot;

  covergroup cg;
    free: coverpoint s;
    limited: coverpoint s {
      option.auto_bin_max = 2;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.free.get_inst_coverage(cov, tot));
    $display("%s: default %0d of %0d", what, cov, tot);
    void'(c.limited.get_inst_coverage(cov, tot));
    $display("%s: auto_bin_max 2 %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    s = IDLE; c.sample(); show("IDLE");
    s = BUSY; c.sample(); show("BUSY");
    s = state_t'(7); c.sample(); show("7");
    s = DONE; c.sample(); show("DONE");
    $display("coverage: %0.1f", c.free.get_inst_coverage());
  end
endmodule
