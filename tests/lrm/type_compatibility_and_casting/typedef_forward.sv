// A forward typedef can name the basic type that follows, or leave it open.
module top;
  typedef enum color_t;
  typedef struct pair_t;
  typedef union both_t;
  typedef word_t;
  typedef enum {RED, GREEN} color_t;
  typedef struct {int a; byte b;} pair_t;
  typedef union packed {bit [7:0] all; bit [1:0][3:0] half;} both_t;
  typedef logic [15:0] word_t;
  color_t c;
  pair_t p;
  both_t u;
  word_t w;
  initial begin
    c = GREEN;
    p.b = 7;
    u.all = 8'hA5;
    $display("enum %0d", c);
    $display("struct %0d", p.b);
    $display("union %h", u.half[1]);
    $display("open %0d", $bits(w));
  end
endmodule
