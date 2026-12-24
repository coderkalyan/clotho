// 11.4.13: any singular left operand is allowed; class handles match by ==.
module top;
  class C;
    int v;
  endclass
  C x, y, same, other, none;
  initial begin
    x = new;
    y = new;
    same = y;
    other = new;
    $display("same object %b", same inside {x, y});
    $display("equal contents %b", other inside {x, y});
    $display("null %b", none inside {x, null});
  end
endmodule
