// 7.2.1: bits of a packed structure are selected as if it were a packed
// array [n-1:0]. The structure is the one in the clause's example.
module t;
  struct packed signed {
    int       a;
    shortint  b;
    byte      c;
    bit [7:0] d;
  } pack1;
  int i;

  initial begin
    pack1.a = 32'h01234567;
    pack1.b = 16'h89AB;
    pack1.c = 8'hCD;
    pack1.d = 8'hEE;
    $display("%h", pack1[15:8]);
    $display("%h", pack1[63:32]);
    $display("%b %b", pack1[0], pack1[1]);
    $display("%h", pack1[20:12]);
    i = 16;
    $display("%h", pack1[i +: 8]);
  end
endmodule
