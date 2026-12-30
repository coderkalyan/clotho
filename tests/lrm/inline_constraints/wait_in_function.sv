// A wait on a function whose inline block reads a virtual interface follows the handle of
// the object the call is made on, whatever the receiver is: a formal, an element, a member,
// or none (9.4.2, 18.7).
interface ifc;
  logic [3:0] x = 0;
endinterface

module t;
  class O;
    virtual ifc v;
    rand bit [3:0] y;
  endclass

  class C;
    virtual ifc v;
    rand bit [3:0] y;
    O o = new;
    O arr[2];
    int i = 1;
    function bit formal(O p);
      return p.randomize() with { v.x == 1; } != 0;
    endfunction
    function bit element();
      return arr[i].randomize() with { v.x == 1; } != 0;
    endfunction
    function bit member();
      return this.o.randomize() with { v.x == 1; } != 0;
    endfunction
    function bit own();
      return randomize() with { v.x == 1; } != 0;
    endfunction
  endclass

  ifc a(), b();
  C c;
  time formal_at, element_at, member_at;

  initial begin
    c = new;
    // The caller's v is never changed: only that of the object each call is made on.
    c.v = a;
    c.o.v = b;
    c.arr[1] = new;
    c.arr[1].v = b;
    fork
      begin wait (c.formal(c.o)); formal_at = $time; end
      begin wait (c.element()); element_at = $time; end
      begin wait (c.member()); member_at = $time; end
    join_none
    #5 b.x = 1;
    #1 b.x = 0;
    $display("formal %0t element %0t member %0t", formal_at, element_at, member_at);
    c.v = b;
    fork
      begin wait (c.own()); $display("own %0t", $time); end
    join_none
    #4 b.x = 1;
    #1 $finish;
  end
endmodule
