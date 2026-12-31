// Ruling on 9.2.2.2.1: a handle that is used to reach an object adds nothing to the sensitivity of `always_comb`, also
// one in an array. `@*` waits for it.
module top;
  class C; byte a; endclass
  C first, other;
  C arr [2];
  logic [15:0] comb, star;
  always_comb comb = {>>{arr}};
  always @* star = {>>{arr}};
  initial begin
    first = new;
    other = new;
    first.a = 1;
    other.a = 2;
    arr = '{first, first};
    #1 arr[0] = other;
    #1 $display("%h", star);
    $display("%h", comb);
  end
endmodule
