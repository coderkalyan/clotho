// 18.16: the statement of a branch may be null.
module top;
  int x;

  initial begin
    randcase
      1 : ;
      0 : x = 1;
    endcase
    $display("x=%0d", x);
  end
endmodule
