// 20.6.1 f, h: packed structs and unions are named like unpacked structs.
module top;
  typedef struct packed {logic a;} sp_t;
  typedef union {int i; byte b;} un_t;
  sp_t s;
  un_t u;
  initial begin
    $display("%s", $typename(s));
    $display("%s", $typename(u));
  end
endmodule
