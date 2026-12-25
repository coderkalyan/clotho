// 7.2 (Syntax 7-1): a packed structure can have packed dimensions, giving a
// packed array of structures that is also one vector.
module t;
  struct packed {
    logic [3:0] a;
    logic [3:0] b;
  } [2:0] arr;
  int i;

  initial begin
    arr = 24'h123456;
    $display("%h %h %h", arr[2], arr[2].a, arr[0].b);
    i = 1;
    $display("%h", arr[i].b);
    arr[i].a = 4'hF;
    $display("%h", arr);
  end
endmodule
