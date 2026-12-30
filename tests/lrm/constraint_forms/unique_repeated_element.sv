// An array element that is listed beside its whole array is one member, and all elements of
// the array differ. 18.5.4 does not mention repetition, so this is a ruling on its "group of
// variables".
module t;
  class C;
    rand bit [1:0] a[3];
    constraint u { unique {a[0], a}; }
  endclass

  C c;
  bit failed, equal;

  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failed = 1;
      if (c.a[0] == c.a[1] || c.a[0] == c.a[2] || c.a[1] == c.a[2]) equal = 1;
    end
    $display("failed: %0d", failed);
    $display("elements can be equal: %0d", equal);
  end
endmodule
