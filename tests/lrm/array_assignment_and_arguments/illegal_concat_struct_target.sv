module top;
  typedef struct {
    int id;
    int code;
  } rec_t;
  int x;
  int y;
  rec_t r;
  initial begin
    r = {x, y};
  end
endmodule
