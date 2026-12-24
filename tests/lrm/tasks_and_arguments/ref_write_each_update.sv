module top;
  class C;
    int p;
    string s;
  endclass
  typedef struct {
    int a;
    int b;
  } record_t;
  logic x = 1'b0;
  C o = new;
  record_t v;
  task automatic pulse_logic(ref logic r);
    #1 r = 1'b1;
    #1 r = 1'b0;
    #3;
  endtask
  task automatic pulse_int(ref int r);
    #1 r = 1;
    #1 r = 0;
    #3;
  endtask
  task automatic write_string(ref string r);
    #1 r = "x";
    #1 r = "y";
    #3;
  endtask
  task automatic pulse_member(ref record_t r);
    #1 r.a = 1;
    #1 r.a = 0;
    #3;
  endtask
  initial forever @(x) $display("variable %b at %0d", x, $time);
  initial forever @(o.p) $display("property %0d at %0d", o.p, $time);
  initial forever @(o.s) $display("string property %s at %0d", o.s, $time);
  initial forever @(v.a) $display("member %0d at %0d", v.a, $time);
  initial begin
    pulse_logic(x);
    pulse_int(o.p);
    write_string(o.s);
    pulse_member(v);
  end
endmodule
