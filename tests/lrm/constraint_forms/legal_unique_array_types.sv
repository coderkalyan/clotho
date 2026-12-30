// The type of an array member is that of its leaf elements. byte and bit signed [7:0] are
// equivalent (18.5.4, 6.22.2).
module t;
  class C;
    rand byte a[2];
    rand bit signed [7:0] b;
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
