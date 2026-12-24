// 6.19.2, 6.19.5: each generated name is a member of its own to the methods. In jmp[7:6] the
// numbers in the names fall, while the values still rise.
module top;
  enum {add = 3, sub[2], jmp[7:6]} v;
  initial begin
    $display("num %0d", v.num());
    v = add;
    for (int i = 0; i < 6; i++) begin
      $display("%s %0d", v.name(), v);
      v = v.next();
    end
  end
endmodule
