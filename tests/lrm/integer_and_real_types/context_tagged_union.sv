// 10.8: the value of a tagged union expression converts to the member's type.
module top;
  typedef union tagged {
    void Invalid;
    int  Valid;
  } maybe_int;
  maybe_int u;
  initial begin
    u = tagged Valid (2.5);
    $display("%0d", u.Valid);
  end
endmodule
