// A pattern variable around a call belongs to the scope containing it: the object's names
// come first, local:: finds it, and an argument of the call names a property of the object
// whatever that scope declares (12.6, 18.7, 18.7.1, 18.11).
module t;
  class C;
    rand int z;
    int n = 70;
  endclass

  typedef union tagged { int Valid; void None; } u_t;

  C c = new;
  u_t u = tagged Valid 8;
  int five[$] = '{5}, found[$];

  initial begin
    if (u matches tagged Valid .n &&& c.randomize() with { z == n; } == 1)
      $display("object first %0d", c.z);
    if (u matches tagged Valid .m &&& c.randomize() with { z == m; } == 1)
      $display("pattern %0d", c.z);
    if (u matches tagged Valid .n &&& c.randomize() with { z == local::n; } == 1)
      $display("local pattern %0d", c.z);
    c.z = 0;
    found = five.find(z) with (c.randomize(z) with { z == 3; } == 1);
    $display("argument %0d %0d", c.z, found.size());
  end
endmodule
