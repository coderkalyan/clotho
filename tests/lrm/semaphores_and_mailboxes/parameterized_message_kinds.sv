// 15.4.3, 15.4.5, 15.4.9: a parameterized mailbox delivers messages of any
// singular type unchanged, both to a waiting get() and after storing them.
module top;
  class packet;
    int n;
  endclass

  typedef enum {RED, GREEN} color_t;

  mailbox #(real) reals = new;
  mailbox #(logic [99:0]) vectors = new;
  mailbox #(packet) handles = new;
  mailbox #(color_t) colors = new;
  mailbox #(string) strings = new;

  real r_sent = 1.5, r, r2;
  logic [99:0] v_sent = {4'b10xz, 92'd5, 4'bzx01}, v, v2;
  packet p_sent = new, p, p2;
  color_t c_sent = GREEN, c, c2;
  string s_sent = "text", s;

  initial reals.get(r);
  initial vectors.get(v);
  initial handles.get(p);
  initial colors.get(c);
  initial strings.get(s);

  initial begin
    #1 reals.put(r_sent);
    vectors.put(v_sent);
    handles.put(p_sent);
    colors.put(c_sent);
    strings.put(s_sent);
    #1 $display("waiting, real: %0.2f", r);
    $display("waiting, vector: %b %0d %b", v[99:96], v[95:4], v[3:0]);
    $display("waiting, same object: %0d", p == p_sent);
    $display("waiting, enum: %0d", c == GREEN);
    $display("waiting, string: %s", s);

    reals.put(r_sent);
    vectors.put(v_sent);
    handles.put(p_sent);
    colors.put(c_sent);
    #1 reals.get(r2);
    $display("stored, real: %0.2f", r2);
    vectors.get(v2);
    $display("stored, vector: %b %0d %b", v2[99:96], v2[95:4], v2[3:0]);
    handles.get(p2);
    $display("stored, same object: %0d", p2 == p_sent);
    colors.get(c2);
    $display("stored, enum: %0d", c2 == GREEN);
  end
endmodule
