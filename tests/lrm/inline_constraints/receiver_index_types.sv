// Indexes that differ in the width or signedness of an operation can select different elements,
// so such a name is not the receiver's: it is state. A class constraint holds them apart too
// (11.6, 11.8, 18.7.1).
module t;
  class C;
    rand bit [3:0] a[5];
    bit [1:0] k = 3;
    constraint c { a[k + 2'd1] == 3; a[k + 1] == 5; }
  endclass

  class D;
    rand bit [7:0] x;
  endclass

  class H;
    bit [1:0] k = 3;
    D d[16];
    function void run();
      foreach (d[i]) d[i] = new;
      d[4].x = 7;
      d[15].x = 9;
      void'(d[k + 2'd1].randomize() with { x == local::d[k + 1].x; });
      $display("width %0d", d[0].x);
      void'(d[2'(k + 1)].randomize() with { x == local::d[k + 1].x; });
      $display("cast %0d", d[0].x);
      void'(d[{k + 2'd1}].randomize() with { x == local::d[{k + 1}].x; });
      $display("concatenation %0d", d[0].x);
      void'(d[$unsigned(k + 2'd1)].randomize() with { x == local::d[$unsigned(k + 1)].x; });
      $display("system call %0d", d[0].x);
      void'(d[$unsigned(4'(k))].randomize() with { x == local::d[$unsigned(4'($signed(k)))].x; });
      $display("signedness %0d", d[3].x);
    endfunction
  endclass

  initial begin
    automatic C c = new;
    automatic H h = new;
    $display("class %0d %0d %0d", c.randomize(), c.a[0], c.a[4]);
    h.run();
  end
endmodule
