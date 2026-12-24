// 8.24: an out-of-block body sees every declaration of the class, also those after the
// prototype, ahead of the declarations around it.
int n = 100;
int late = 200;
int inherited = 300;
typedef shortint late_t;

class B;
  int inherited = 3;
endclass

class C extends B;
  extern function void show();
  local int n = 1;
  static int late = 2;
  typedef byte late_t;
endclass

function void C::show();
  late_t x;
  $display("local property %0d", n);
  $display("static property %0d", late);
  $display("inherited property %0d", inherited);
  $display("type %0d", $bits(x));
endfunction

module t;
  C c = new;
  initial c.show();
endmodule
