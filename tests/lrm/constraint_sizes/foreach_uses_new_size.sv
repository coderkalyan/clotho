// In the loop, size() is the size chosen by this call, not the one from before it.
// The loop covers the elements of the resized array.
module top;
  class C;
    int n;
    rand bit [7:0] d[];
    constraint sizes { d.size() == n; }
    constraint elements { foreach (d[i]) d[i] == d.size() - i; }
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
    c.d = new[5];
    call(3);
    call(4);
  end
endmodule
