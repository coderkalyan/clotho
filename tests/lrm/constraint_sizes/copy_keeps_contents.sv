// An assignment copies the elements. A call that resizes the original and
// randomizes its elements does not change the copy.
module top;
  class C;
    int n;
    rand bit [7:0] d[];
    constraint c { d.size() == n; }
  endclass

  C c;
  bit [7:0] copy[];
  int ok;

  task call(int n);
    c.n = n;
    ok = c.randomize();
    $write("ok=%0d size=%0d copy:", ok, c.d.size());
    for (int i = 0; i < copy.size(); i++) $write(" %0d", copy[i]);
    $write("\n");
  endtask

  initial begin
    c = new;
    c.d = '{11, 22};
    copy = c.d;
    call(4);
    call(1);
  end
endmodule
