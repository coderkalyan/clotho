// 8.29: an object is kept while no variable names it: under construction, as an
// argument value, and in a mailbox. The garbage invites the simulator to
// reclaim memory meanwhile; no amount guarantees that it does.
class Junk;
  int data[1024];
endclass

function automatic void make_garbage();
  Junk junk;
  repeat (2000) junk = new;
endfunction

class C;
  int id, seen;
  function new(int id);
    this.id = id;
    make_garbage();
    seen = this.id;
  endfunction
endclass

module top;
  C c, p;
  mailbox #(C) box = new;

  function automatic C make(int id);
    make = new(id);
  endfunction

  function automatic void show_pair(C a, C b);
    $display("arguments %0d %0d", a.id, b.id);
  endfunction

  initial begin
    c = new(5);
    $display("constructed %0d %0d", c.id, c.seen);

    show_pair(make(1), make(2));

    p = new(4);
    box.put(p);
    p = null;
    repeat (3) #1 make_garbage();
    box.get(p);
    $display("mailbox %0d", p.id);
  end
endmodule
