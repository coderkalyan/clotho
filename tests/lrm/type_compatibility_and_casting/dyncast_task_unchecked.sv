// The compiler does not type check a $cast task, so an invalid one that never runs is harmless.
module top;
  typedef struct {byte a; byte b;} from_t;
  typedef struct {shortint x;} to_t;
  from_t f;
  to_t t;
  bit run = 0;
  initial begin
    if (run) $cast(t, f);
    $display("done");
  end
endmodule
