// A set expression may be a call of a function that returns a dynamic array.
module test;
  typedef int array_t[];
  bit [3:0] a;
  int cov, tot;

  function automatic array_t squares(int n);
    array_t r;
    r = new[n];
    for (int i = 0; i < n; i++)
      r[i] = i * i;
    return r;
  endfunction

  covergroup cg (int n);
    cp: coverpoint a {
      bins b[] = squares(n);
    }
  endgroup

  cg c;

  task show(string what);
    void'(c.cp.get_inst_coverage(cov, tot));
    $display("%s: %0d of %0d", what, cov, tot);
  endtask

  initial begin
    c = new(4);
    a = 5; c.sample(); show("5");
    a = 9; c.sample(); show("9");
  end
endmodule
