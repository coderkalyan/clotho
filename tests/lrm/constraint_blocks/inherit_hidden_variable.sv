// An inherited constraint restricts the variable of its own class, also when a derived
// class declares a variable of the same name (18.5.2, 8.14).
module t;
  class B;
    rand bit [7:0] x;
    constraint base { x == 100; }
  endclass

  class D extends B;
    rand bit [7:0] x;
    constraint derived { x == 200; }
  endclass

  B b;
  D d;
  int ret;

  initial begin
    d = new;
    b = d;
    ret = d.randomize();
    $display("returned %0d: base %0d derived %0d", ret, b.x, d.x);
  end
endmodule
