// A set expression may be a queue passed to the covergroup, and is evaluated
// when the covergroup is constructed.
module test;
  typedef int queue_t[$];
  queue_t q;
  bit [3:0] a;
  int cov, tot;

  covergroup cg (queue_t vals);
    cp: coverpoint a {
      bins b[] = vals;
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    q.push_back(1);
    q.push_back(2);
    c = new(q);
    q.push_back(3);
    a = 3; c.sample(); show("3");
    a = 2; c.sample(); show("2");
  end
endmodule
