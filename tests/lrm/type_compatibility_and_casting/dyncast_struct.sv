// $cast with an aggregate needs assignment compatibility: where only a bit-stream cast would
// convert, the function returns 0, with no error at compile time.
module top;
  typedef struct {byte a; byte b;} from_t;
  typedef struct {shortint x;} to_t;
  from_t f;
  to_t t;
  shortint n = 9;
  int ok;
  initial begin
    f.a = 1;
    f.b = 2;
    t.x = 9;
    ok = $cast(t, f);
    $display("struct %0d %0d", ok, t.x);
    ok = $cast(n, f);
    $display("integral %0d %0d", ok, n);
    t = to_t'(f);
    $display("static %h", t.x);
  end
endmodule
