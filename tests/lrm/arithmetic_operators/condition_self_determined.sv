// 11.6.1, 12.4, a ruling: the condition of if, while, for, do and wait is part
// of no other expression, so it is self-determined and a 4-bit sum in it loses
// its carry. The comparison with 0 in 12.4 describes the test, not a size.
module test;
  logic [3:0] a = 4'd8, b = 4'd8;
  int n;
  initial begin
    if (a + b) $display("if: true");
    else       $display("if: false");

    n = 0;
    while (a + b) begin
      n++;
      break;
    end
    $display("while: %0d passes", n);

    n = 0;
    for (int i = 0; a + b; i++) begin
      n++;
      break;
    end
    $display("for: %0d passes", n);

    n = 0;
    do begin
      n++;
      if (n == 2) break;
    end while (a + b);
    $display("do: %0d passes", n);

    // the sum becomes 17, which is 1 in 4 bits, at time 5
    fork
      begin
        wait (a + b);
        $display("wait: ends at %0d", $time);
      end
      #5 b = 4'd9;
    join
  end
endmodule
