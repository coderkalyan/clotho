// 9.4.2.2, example 6: variables in a case expression, a case item and an if
// condition are waited for, also in branches that did not execute.
module top;
  int sel = 0, item1 = 10, item2 = 20, y = 0;
  logic go = 0;

  always @* begin
    case (sel)
      item1: y = 1;
      item2: if (go) y = 2;
      default: y = 3;
    endcase
    $display("ran at %0d", $time);
  end

  initial begin
    #1 sel = 5;
    #1 item1 = 11;
    #1 item2 = 21;
    #1 go = 1;
  end
endmodule
