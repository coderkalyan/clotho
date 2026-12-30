// 6.24.3: the fixed-size items of every array element are set aside before the first dynamic item is sized.
module top;
  typedef struct {
    byte head;
    byte body [$];
  } item_t;
  typedef item_t pair_t [2];
  pair_t p;
  initial begin
    p = pair_t'(32'h01020304);
    for (int i = 0; i < 2; i++) begin
      $write("head %h body %0d:", p[i].head, p[i].body.size());
      for (int j = 0; j < p[i].body.size(); j++) $write(" %h", p[i].body[j]);
      $write("\n");
    end
  end
endmodule
