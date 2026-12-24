// 18.16: a randcase_item starts with an expression; there is no default item.
module top;
  int x;

  initial
    randcase 1 : x = 1; default : x = 2; endcase
endmodule
