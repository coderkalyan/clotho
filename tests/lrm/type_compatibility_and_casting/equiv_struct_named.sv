// Two typedefs of unpacked structs with the same members are nonequivalent types.
module top;
  typedef struct {int A; int B;} one_t;
  typedef struct {int A; int B;} two_t;
  one_t v;
  two_t w;
  initial begin
    w = v;
    $display("done");
  end
endmodule
