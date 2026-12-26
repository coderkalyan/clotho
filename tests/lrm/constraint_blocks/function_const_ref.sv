// A const ref argument is allowed. The function sees the new values of all elements of the array
// (18.5.11).
module t;
  class C;
    rand bit [3:0] a[4];
    rand bit [5:0] total;
    function bit [5:0] add_all(const ref bit [3:0] v[4]);
      add_all = 0;
      foreach (v[i]) add_all += v[i];
    endfunction
    constraint c { total == add_all(a); }
  endclass

  C c;
  int failures;
  bit wrong;
  bit [5:0] expected_total;

  initial begin
    c = new;
    repeat (500) begin
      if (c.randomize() != 1) failures++;
      expected_total = 0;
      foreach (c.a[i]) expected_total += c.a[i];
      if (c.total != expected_total) wrong = 1;
    end
    $display("failures: %0d", failures);
    $display("total: %s", wrong ? "wrong" : "ok");
  end
endmodule
