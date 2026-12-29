// Two objects whose handles form a ring take part once each, and the soft constraint of each holds
// (18.5.8, 18.5.13.1). Nothing contradicts them, so their relative priority does not count.
module t;
  class Node;
    int preferred;
    rand bit [3:0] v;
    rand Node next;
    constraint c { soft v == preferred; }
    function new(int preferred);
      this.preferred = preferred;
    endfunction
  endclass

  Node a, b;
  int ret;

  initial begin
    a = new(1);
    b = new(2);
    a.next = b;
    b.next = a;
    ret = a.randomize();
    $display("returned %0d: %0d %0d", ret, a.v, b.v);
  end
endmodule
