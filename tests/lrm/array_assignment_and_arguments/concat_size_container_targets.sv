// 7.6, 10.10: a concatenation with another number of elements than its fixed-size array assigns
// nothing, also where it is one part of what a queue, a dynamic array or a cast is made of.
module top;
  typedef int two [2];
  typedef two twos [$];
  typedef struct { twos qm; int k; } holder;
  typedef struct { int a [2]; string s; } from_t;
  typedef struct { int b [2]; string t; } to_t;

  int x [$];
  two other = '{3, 4};
  holder h = '{'{'{7, 8}}, 5};
  twos lit = '{'{7, 8}}, cat = '{'{7, 8}}, timed = '{'{7, 8}}, late = '{'{7, 8}}, nba = '{'{7, 8}};
  two dlit [] = '{'{7, 8}}, dnew [] = '{'{7, 8}}, dcat [] = '{'{7, 8}};
  int flat [$] = '{7, 8};
  to_t w = '{'{7, 8}, "old"};
  bit c = 1;

  initial begin
    for (int pass = 0; pass < 2; pass++) begin
      if (pass == 0) x = '{1, 2, 3};
      else x = '{4, 5};
      h = '{qm: '{{x}}, k: 1};
      lit = '{{x}, '{1, 2}};
      cat = {cat, two'({x})};
      dlit = '{{x}, '{1, 2}};
      dnew = new[2]('{{x}});
      dcat = {two'({x})};
      flat = c ? two'({x}) : other;
      w = to_t'(from_t'{a: {x}, s: "new"});
      timed = #1 '{{x}};
      late <= #1 '{{x}};
      nba <= '{{x}};
      #2;
      begin
        // A new variable has nothing to keep: it is its type's default.
        automatic twos fresh = '{{x}};
        $display("%p", fresh);
      end
      $display("%p", h);
      $display("%p %p", lit, cat);
      $display("%p %p %p", dlit, dnew, dcat);
      $display("%p %p", flat, w);
      $display("%p %p %p", timed, late, nba);
    end
  end
endmodule
