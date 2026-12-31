// 9.4.2.2, 11.4.14.3: an unpack reads the handles in its target and writes their objects, so @* waits for a new handle,
// also one in an array or a structure.
module top;
  class C;
    byte a;
  endclass
  typedef struct {
    C h;
  } holder_t;
  C one, arr [2];
  holder_t s;
  logic [7:0] v = 8'h11;
  always @* {>>{one}} = v;
  always @* {>>{arr}} = {v, v};
  always @* {>>{s}} = v;
  initial begin
    #1;
    one = new;
    s.h = new;
    arr[1] = new;
    #1 $display("%h %h %h", one.a, arr[1].a, s.h.a);
    v = 8'h22;
    #1 $display("%h %h %h", one.a, arr[1].a, s.h.a);
  end
endmodule
