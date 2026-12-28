// pre_randomize() gives the array a new size. The call randomizes the elements
// that exist after it, and the loop covers them.
module top;
  class C;
    int n;
    rand bit [7:0] d[];
    constraint c { foreach (d[i]) d[i] == i + 1; }
    function void pre_randomize();
      d = new[n];
    endfunction
  endclass

  C c;
  int ok;

  task call(int n);
    c.n = n;
    ok = c.randomize();
    $write("ok=%0d size=%0d:", ok, c.d.size());
    for (int i = 0; i < c.d.size(); i++) $write(" %0d", c.d[i]);
    $write("\n");
  endtask

  initial begin
    c = new;
    call(3);
    call(1);
    call(4);
  end
endmodule
