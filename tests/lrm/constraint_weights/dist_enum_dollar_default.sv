// Beside a $ range over an enum, default covers the other values of the base type (18.5.3, 6.19.4).
module t;
  typedef enum bit [3:0] {A, B, C} letter;

  class Item;
    rand letter e;
    constraint c { e dist {[$:A] := 1, default :/ 1}; }
  endclass

  Item d;
  int of_d[3];
  bit failed;

  initial begin
    d = new;
    repeat (200) begin
      if (d.randomize() != 1) failed = 1;
      of_d[d.e]++;
    end
    if (failed) $display("a call failed");
    $display("values: %0d %0d %0d", of_d[0] > 0, of_d[1] > 0, of_d[2] > 0);
  end
endmodule
