// A with expression may call a function with item as its argument.
module test;
  bit [2:0] a;
  int cov, tot;

  function automatic bit odd(bit [2:0] v);
    return v[0];
  endfunction

  covergroup cg;
    cp: coverpoint a {
      bins b[] = {[0:7]} with (odd(item));
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new;
    a = 4; c.sample(); show("4");
    a = 5; c.sample(); show("5");
  end
endmodule
