// The leaf elements of an array have a type equivalent to that of the other members (6.22.2).
module t;
  class C;
    rand byte a[2];
    rand bit [7:0] b;
    constraint u { unique {a, b}; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("returned %0d", ok);
  end
endmodule
