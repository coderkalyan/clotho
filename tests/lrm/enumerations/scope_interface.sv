// 6.19, 23.9: an enumeration may be declared in an interface and used through its instance.
interface link;
  typedef enum {IDLE, BUSY} state_t;
  state_t st;
  function void start();
    st = BUSY;
  endfunction
endinterface

module top;
  link a();
  link b();
  initial begin
    a.start();
    $display("%s %s", a.st.name(), b.st.name());
  end
endmodule
