// 12.4.2: an explicit else means that no matching condition is no violation of
// priority-if. unique_if_nested_begin shows the same for unique-if.
module top;
  logic a = 0, b = 0;

  initial begin
    priority if (a) $display("a");
    else if (b)     $display("b");
    else            $display("else");
  end
endmodule
