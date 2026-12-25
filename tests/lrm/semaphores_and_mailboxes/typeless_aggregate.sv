// 15.4.3, G.4, 6.4, a ruling: a message of a typeless mailbox shall be singular, which an unpacked structure is not.
module top;
  typedef struct {
    int a;
    string s;
  } record_t;

  mailbox m = new;
  record_t r;

  initial begin
    r.a = 1;
    m.put(r);
    $display("num: %0d", m.num());
  end
endmodule
