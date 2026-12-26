// Parameters and enumeration constants of the object's class are found before those of the
// caller, and a parameter has the value of the handle's specialization (18.7, 18.7.1).
module t;
  localparam int N = 1000;
  typedef enum int {LOW = 2000, HIGH = 3000} caller_level_t;

  class C #(int N = 4);
    typedef enum int {LOW = 10, HIGH = 20} level_t;
    rand bit [15:0] x, y;
  endclass

  C #(7) c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize() with { x == N; y == HIGH; };
    $display("returned %0d: %0d %0d", ret, c.x, c.y);
  end
endmodule
