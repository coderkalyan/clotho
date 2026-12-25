// 18.8: rand_mode() on one element of an array of handles makes that object
// state for the call. Its inner modes and the other elements stay active. The
// last line tells which objects changed in 20 calls. A correct simulator fails
// with probability 2**-640.
class Item;
  rand int v;
endclass

class C;
  rand Item arr [2];
  function new();
    foreach (arr[i]) arr[i] = new;
  endfunction
endclass

module top;
  C p = new;
  int ok, old_0, old_1;
  bit changed_0, changed_1;

  initial begin
    p.arr[1].rand_mode(0);
    $display("element modes %0d %0d", p.arr[0].rand_mode(), p.arr[1].rand_mode());
    $display("inner modes %0d %0d", p.arr[0].v.rand_mode(), p.arr[1].v.rand_mode());
    repeat (20) begin
      old_0 = p.arr[0].v;
      old_1 = p.arr[1].v;
      ok += p.randomize();
      if (p.arr[0].v != old_0) changed_0 = 1;
      if (p.arr[1].v != old_1) changed_1 = 1;
    end
    $display("ok=%0d changed %0d %0d", ok, changed_0, changed_1);
  end
endmodule
